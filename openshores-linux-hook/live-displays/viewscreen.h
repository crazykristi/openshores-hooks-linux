// Viewscreens: walls marked "#osd1-view", which show what is outside behind them as if
// the ship were not there. Included by hook.cpp only, inside its namespace.
//
// One extra picture a frame does for all of them: the game's own drawing of the solar
// system, asked for once more from the player's own eye before the real one, into a
// framebuffer of the hook's, with the player's ship left out. A viewscreen then shows the
// part of that picture that lies behind it on the screen, so what is seen shifts as
// through glass, and planes on several decks join up by themselves. The game decides
// what is drawn, as always: a cloaked ship stays hidden. Only while a viewscreen is in
// sight (an occlusion query on it tells), and never when switched off.

typedef void (*RenderEnvironmentFn)(DaSolarSystem*, const AuMatrix4x4&, const AuMatrix4x4&, const AuMatrix4x4&, AuAtomRenderInfo&, DaPerson*);
typedef void (*RenderArenaFn)(DaArena*, const AuMatrix4x4&, const AuMatrix4x4&, const AuMatrix4x4&, AuAtomRenderInfo&, DaPerson*);
typedef void (*RenderObjectFn)(DaSc*, const AuMatrix4x4&, AuAtomRenderInfo&, AuModelMatrixHash&, const DaPerson*, AuRenderLastMap&, RENDERPASS,
		DaAtomList&, DaAtomList&, DaAtomList&, DaAtomList&, DaAtomList&, DaAtomList&);
RenderEnvironmentFn g_renderEnvironment = 0;
RenderArenaFn g_renderArena = 0;		// An arena is a small universe of its own, with its own drawing.
RenderObjectFn g_renderObject = 0;
bool g_viewsOn = false;			// Taken over, and no error yet.
bool g_outside = false;			// Drawing the extra picture now.

#ifndef GL_ANY_SAMPLES_PASSED
#define GL_ANY_SAMPLES_PASSED 0x8C2F
#endif
#ifndef GL_TIMESTAMP
#define GL_TIMESTAMP 0x8E28
#endif

struct Outside
{
	GLuint framebuffer = 0, colour = 0, depth = 0, program = 0, array = 0, buffer = 0;
	int width = 0, height = 0;		// The picture's.
	bool failed = false, fresh = false;	// Fresh: made in this frame.
	GLuint asked[4] = { 0, 0, 0, 0 };	// Was one in sight? The answer comes a few frames later.
	bool waiting[4] = { false, false, false, false };
	int turn = 0;
	bool seen = true;
	int checks = 5;
	// What it costs.
	GLuint clock[4][2] = { { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 } };
	bool timing[4] = { false, false, false, false };
	int tick = 0, frames = 0, timed = 0;
	double cpu = 0, gpu = 0, told = 0;
};
Outside g_view;

// "off", "half" (of the window's width and height) or "full".
QString ViewsChosen(double now)
{
	static QString chosen = "full";
	static double looked = -100;
	if(now - looked < 2)
		return chosen;
	looked = now;
	const QSettings settings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher/settings.ini", QSettings::IniFormat);
	const QByteArray mine = qgetenv("LIVE_VIEWSCREENS");		// Without the launcher.
	const QString was = chosen;
	chosen = mine.isEmpty() ? settings.value("options/live-displays/viewscreens", "full").toString() : QString::fromLatin1(mine);
	if(chosen != was)
		Log("viewscreens: %s", qPrintable(chosen));
	return chosen;
}

// The picture's framebuffer, as large as asked for.
bool ViewTarget(AuOpenGLFunctions& gl, int width, int height)
{
	Outside& v = g_view;
	if(v.framebuffer && v.width == width && v.height == height)
		return true;
	GLint texture, buffer, framebuffer;
	gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
	gl.glGetIntegerv(GL_RENDERBUFFER_BINDING, &buffer);
	gl.glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
	if(!v.framebuffer)
	{
		gl.glGenFramebuffers(1, &v.framebuffer);
		gl.glGenTextures(1, &v.colour);
		gl.glGenRenderbuffers(1, &v.depth);
	}
	gl.glBindTexture(GL_TEXTURE_2D, v.colour);
	gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
	gl.glBindRenderbuffer(GL_RENDERBUFFER, v.depth);
	gl.glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);		// As the game's window has: its clouds copy it.
	gl.glBindFramebuffer(GL_FRAMEBUFFER, v.framebuffer);
	gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, v.colour, 0);
	gl.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, v.depth);
	const bool whole = gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	gl.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
	gl.glBindRenderbuffer(GL_RENDERBUFFER, buffer);
	gl.glBindTexture(GL_TEXTURE_2D, texture);
	v.width = width;
	v.height = height;
	if(!whole)
	{
		v.failed = true;
		Log("no viewscreens: a picture of %d x %d can't be drawn into", width, height);
	}
	return whole;
}

bool ViewProgram(AuOpenGLFunctions& gl)
{
	Outside& v = g_view;
	if(v.program || v.failed)
		return v.program;
	static const char* const vertex = "#version 150 core\nin vec3 position; uniform mat4 pmv;\nvoid main() { gl_Position = pmv * vec4(position, 1.0); }\n";
	static const char* const fragment = "#version 150 core\nuniform sampler2D tex; uniform vec4 window; out vec4 fragColor;\n"
			"void main() { fragColor = vec4(texture(tex, (gl_FragCoord.xy - window.xy) / window.zw).rgb, 1.0); }\n";
	const GLuint program = gl.glCreateProgram();
	for(const GLenum kind : { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER })
	{
		const GLuint part = gl.glCreateShader(kind);
		gl.glShaderSource(part, 1, kind == GL_VERTEX_SHADER ? &vertex : &fragment, 0);
		gl.glCompileShader(part);
		gl.glAttachShader(program, part);
		gl.glDeleteShader(part);
	}
	gl.glBindAttribLocation(program, 0, "position");
	gl.glBindFragDataLocation(program, 0, "fragColor");
	gl.glLinkProgram(program);
	GLint linked = 0;
	gl.glGetProgramiv(program, GL_LINK_STATUS, &linked);
	if(!linked)
	{
		char why[500] = "";
		gl.glGetProgramInfoLog(program, sizeof why, 0, why);
		Log("no viewscreens: the shader does not link: %s", why);
		gl.glDeleteProgram(program);
		v.failed = true;
		return false;
	}
	v.program = program;
	gl.glGenVertexArrays(1, &v.array);
	gl.glGenBuffers(1, &v.buffer);
	gl.glBindVertexArray(v.array);
	gl.glBindBuffer(GL_ARRAY_BUFFER, v.buffer);
	gl.glEnableVertexAttribArray(0);
	gl.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(GLfloat), 0);
	gl.glGenQueries(4, v.asked);
	return true;
}

// The planes, over their static pictures, in the ship's own drawing. Also asks whether any of it is in sight.
void DrawViews(AuOpenGLFunctions& gl, const AuMatrix4x4& pmv, const QList<live::Display>& views)
{
	Outside& v = g_view;
	const Kept kept(gl);
	if(views.isEmpty() || !ViewProgram(gl))
		return;
	for(int i = 0; i < 4; i++)
		if(v.waiting[i])
		{
			GLuint ready = 0, any = 0;
			gl.glGetQueryObjectuiv(v.asked[i], GL_QUERY_RESULT_AVAILABLE, &ready);
			if(!ready)
				continue;
			gl.glGetQueryObjectuiv(v.asked[i], GL_QUERY_RESULT, &any);
			v.waiting[i] = false;
			v.seen = any;
		}
	QVector<GLfloat> vertices;
	const auto add = [&](const AuPoint& p) { vertices << float(p.x) << float(p.y) << float(p.z); };
	for(const live::Display& d : views)
	{
		const AuPoint out = d.normal * kInFrontFeet;
		add(d.ll + out); add(d.ul + out); add(d.ur + out);		// Clockwise for who looks at it.
		add(d.ur + out); add(d.lr + out); add(d.ll + out);
	}
	GLfloat matrix[16];
	for(int i = 0; i < 16; i++)
		matrix[i] = pmv.GLMatrix()[i];
	GLint window[4];
	gl.glGetIntegerv(GL_VIEWPORT, window);
	GLboolean colours[4];
	gl.glGetBooleanv(GL_COLOR_WRITEMASK, colours);
	gl.glUseProgram(v.program);
	gl.glUniformMatrix4fv(gl.glGetUniformLocation(v.program, "pmv"), 1, GL_FALSE, matrix);
	gl.glUniform4f(gl.glGetUniformLocation(v.program, "window"), window[0], window[1], window[2], window[3]);
	gl.glUniform1i(gl.glGetUniformLocation(v.program, "tex"), 0);
	gl.glActiveTexture(GL_TEXTURE0);
	gl.glBindTexture(GL_TEXTURE_2D, v.fresh ? v.colour : 0);
	gl.glEnable(GL_DEPTH_TEST);
	gl.glDepthFunc(GL_LEQUAL);
	gl.glDepthMask(v.fresh ? GL_TRUE : GL_FALSE);
	gl.glDisable(GL_BLEND);
	gl.glEnable(GL_POLYGON_OFFSET_FILL);
	gl.glPolygonOffset(-2, -2);
	gl.glEnable(GL_CULL_FACE);
	gl.glCullFace(GL_BACK);
	gl.glFrontFace(GL_CW);
	if(!v.fresh)
		gl.glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);		// Only asks: the static picture stays.
	gl.glBindVertexArray(v.array);
	gl.glBindBuffer(GL_ARRAY_BUFFER, v.buffer);
	gl.glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(GLfloat), vertices.constData(), GL_STREAM_DRAW);
	const bool ask = !v.waiting[v.turn];
	if(ask)
		gl.glBeginQuery(GL_ANY_SAMPLES_PASSED, v.asked[v.turn]);
	gl.glDrawArrays(GL_TRIANGLES, 0, vertices.size() / 3);
	if(ask)
	{
		gl.glEndQuery(GL_ANY_SAMPLES_PASSED);
		v.waiting[v.turn] = true;
		v.turn = (v.turn + 1) % 4;
	}
	gl.glColorMask(colours[0], colours[1], colours[2], colours[3]);
}

// The extra picture. 'draw' draws the scene; the ship is left out by RenderObject.
template<class F> void DrawOutside(AuOpenGLFunctions& gl, bool half, double now, F draw)
{
	Outside& v = g_view;
	GLint window[4], framebuffer, depthMask;
	GLfloat clear[4];
	gl.glGetIntegerv(GL_VIEWPORT, window);
	gl.glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
	const int width = qMax(16, half ? window[2] / 2 : window[2]), height = qMax(16, half ? window[3] / 2 : window[3]);
	if(!ViewTarget(gl, width, height))
		return;
	gl.glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
	gl.glGetIntegerv(GL_DEPTH_WRITEMASK, &depthMask);
	if(v.checks > 0)
		for(int i = 0; i < 20 && gl.glGetError() != GL_NO_ERROR; i++) {}		// Not the hook's.

	typedef void (*CounterFn)(GLuint, GLenum);
	typedef void (*ResultFn)(GLuint, GLenum, quint64*);
	const QOpenGLContext* const context = QOpenGLContext::currentContext();
	const CounterFn counter = reinterpret_cast<CounterFn>(context->getProcAddress("glQueryCounter"));
	const ResultFn result = reinterpret_cast<ResultFn>(context->getProcAddress("glGetQueryObjectui64v"));
	const bool timed = counter && result;
	if(timed && !v.clock[0][0])
		gl.glGenQueries(8, &v.clock[0][0]);
	if(timed)
		for(int i = 0; i < 4; i++)
			if(v.timing[i])
			{
				GLuint ready = 0;
				gl.glGetQueryObjectuiv(v.clock[i][1], GL_QUERY_RESULT_AVAILABLE, &ready);
				if(!ready)
					continue;
				quint64 from = 0, to = 0;
				result(v.clock[i][0], GL_QUERY_RESULT, &from);
				result(v.clock[i][1], GL_QUERY_RESULT, &to);
				v.gpu += (to - from) / 1e6;
				++v.timed;
				v.timing[i] = false;
			}
	const bool measure = timed && !v.timing[v.tick];
	const double began = Now();
	if(measure)
		counter(v.clock[v.tick][0], GL_TIMESTAMP);
	{
		const Kept kept(gl);
		gl.glBindFramebuffer(GL_FRAMEBUFFER, v.framebuffer);
		gl.glViewport(0, 0, width, height);
		gl.glDepthMask(GL_TRUE);
		gl.glClearColor(0, 0, 0, 1);
		gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
		gl.glDepthMask(depthMask);
		g_outside = true;
		draw();
		g_outside = false;
	}
	gl.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
	gl.glViewport(window[0], window[1], window[2], window[3]);
	gl.glClearColor(clear[0], clear[1], clear[2], clear[3]);
	if(measure)
	{
		counter(v.clock[v.tick][1], GL_TIMESTAMP);
		v.timing[v.tick] = true;
		v.tick = (v.tick + 1) % 4;
	}
	v.fresh = true;
	v.cpu += (Now() - began) * 1000;
	++v.frames;
	if(v.checks > 0)
	{
		--v.checks;
		const GLenum error = gl.glGetError();
		if(error != GL_NO_ERROR)
		{
			g_viewsOn = v.fresh = false;
			Log("viewscreens off: OpenGL error 0x%x while drawing outside", error);
		}
		else if(!v.checks)
			Log("the viewscreens' drawing works");
	}
	if(v.frames >= 120 && now - v.told > 30)
	{
		Log("viewscreens: %.1f ms on the graphics card and %.1f ms on the processor for each picture of %d x %d (%d pictures)",
				v.timed ? v.gpu / v.timed : 0., v.cpu / v.frames, width, height, v.frames);
		v.told = now;
		v.frames = v.timed = 0;
		v.cpu = v.gpu = 0;
	}
}

// Before the game draws the scene: the extra picture, if one is wanted. 'draw' is the game's own drawing.
template<class F> void WithOutside(AuAtomRenderInfo& ari, const DaPerson* person, F draw)
{
	static int depth = 0;		// One scene's drawing may ask for another's: only the outermost counts.
	if(!g_outside && !depth)
	{
		g_view.fresh = false;
		const double now = Now();
		if(g_on && g_viewsOn && !g_view.failed && g_view.seen && person && !g_ship.views.isEmpty() && person->ParentId().GetID() == g_ship.id &&
				QOpenGLContext::currentContext() == g_context && g_context)
		{
			const QString chosen = ViewsChosen(now);
			if(chosen != "off")
				DrawOutside(*ari.re, chosen == "half", now, draw);
		}
	}
	++depth;
	draw();
	--depth;
}

void RenderEnvironment(DaSolarSystem* self, const AuMatrix4x4& projection, const AuMatrix4x4& farProjection, const AuMatrix4x4& model,
		AuAtomRenderInfo& ari, DaPerson* person)
{
	WithOutside(ari, person, [&]() { g_renderEnvironment(self, projection, farProjection, model, ari, person); });
}

void RenderArena(DaArena* self, const AuMatrix4x4& projection, const AuMatrix4x4& farProjection, const AuMatrix4x4& model,
		AuAtomRenderInfo& ari, DaPerson* person)
{
	WithOutside(ari, person, [&]() { g_renderArena(self, projection, farProjection, model, ari, person); });
}

void RenderObject(DaSc* self, const AuMatrix4x4& projection, AuAtomRenderInfo& ari, AuModelMatrixHash& rmod, const DaPerson* person,
		AuRenderLastMap& last, RENDERPASS pass, DaAtomList& a, DaAtomList& b, DaAtomList& c, DaAtomList& d, DaAtomList& e, DaAtomList& f)
{
	if(g_outside && self->Id().GetID() == g_ship.id)
		return;		// And all aboard with it.
	g_renderObject(self, projection, ari, rmod, person, last, pass, a, b, c, d, e, f);
}
