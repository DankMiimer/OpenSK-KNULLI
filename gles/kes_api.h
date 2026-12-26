/* The OpenGL ES functions the layer calls, looked up when the program starts (kes_gl.c): these handhelds have them in libraries of
 * different names, and they have to come from the one SDL uses. */
#ifndef KES_API_H
#define KES_API_H
#include <GLES3/gl32.h>

#define KES_API(X) \
    X(glActiveTexture) X(glAttachShader) X(glBindBuffer) X(glBindBufferBase) X(glBindBufferRange) X(glBindFramebuffer) \
    X(glBindRenderbuffer) X(glBindSampler) X(glBindTexture) X(glBindVertexArray) X(glBindVertexBuffer) \
    X(glBlendFuncSeparate) X(glBufferData) X(glCheckFramebufferStatus) X(glClear) X(glClearBufferfv) X(glClearColor) X(glClearDepthf) \
    X(glClearStencil) X(glColorMask) X(glCompileShader) X(glCompressedTexSubImage2D) X(glCreateProgram) \
    X(glCreateShader) X(glCullFace) X(glDeleteBuffers) X(glDeleteFramebuffers) X(glDeleteProgram) X(glDeleteShader) \
    X(glDeleteTextures) X(glDepthFunc) X(glDepthMask) X(glDepthRangef) X(glDisable) X(glDrawArrays) X(glDrawElements) \
    X(glDrawElementsInstanced) X(glDrawRangeElements) X(glEnable) X(glEnableVertexAttribArray) X(glFinish) X(glFlush) \
    X(glFramebufferRenderbuffer) X(glFramebufferTexture2D) X(glGenBuffers) X(glGenFramebuffers) X(glGenRenderbuffers) \
    X(glGenSamplers) X(glGenTextures) X(glGenVertexArrays) X(glGetError) X(glGetIntegerv) X(glGetProgramBinary) \
    X(glGetProgramInfoLog) X(glGetProgramiv) X(glGetActiveUniform) X(glGetUniformLocation) X(glUniform4fv) X(glGetShaderInfoLog) X(glGetShaderiv) X(glGetString) \
    X(glInvalidateFramebuffer) X(glLinkProgram) X(glMapBufferRange) X(glPixelStorei) \
    X(glPolygonOffset) X(glProgramBinary) X(glProgramParameteri) X(glReadPixels) X(glRenderbufferStorage) \
    X(glSamplerParameteri) X(glScissor) X(glShaderSource) X(glStencilFuncSeparate) X(glStencilMask) \
    X(glStencilMaskSeparate) X(glStencilOpSeparate) X(glTexParameteri) X(glTexStorage2D) X(glTexSubImage2D) \
    X(glUniform1i) X(glUniform2f) X(glUniform4i) X(glUnmapBuffer) X(glUseProgram) X(glVertexAttribBinding) \
    X(glVertexAttribFormat) X(glVertexBindingDivisor) X(glViewport)

#define X(f) extern __typeof__(f) *kes_##f;
KES_API(X)
#undef X

#ifndef KES_API_PLAIN
#define glActiveTexture kes_glActiveTexture
#define glAttachShader kes_glAttachShader
#define glBindBuffer kes_glBindBuffer
#define glBindBufferBase kes_glBindBufferBase
#define glBindBufferRange kes_glBindBufferRange
#define glBindFramebuffer kes_glBindFramebuffer
#define glBindRenderbuffer kes_glBindRenderbuffer
#define glBindSampler kes_glBindSampler
#define glBindTexture kes_glBindTexture
#define glBindVertexArray kes_glBindVertexArray
#define glBindVertexBuffer kes_glBindVertexBuffer
#define glBlendFuncSeparate kes_glBlendFuncSeparate
#define glBufferData kes_glBufferData
#define glCheckFramebufferStatus kes_glCheckFramebufferStatus
#define glClear kes_glClear
#define glClearBufferfv kes_glClearBufferfv
#define glClearColor kes_glClearColor
#define glClearDepthf kes_glClearDepthf
#define glClearStencil kes_glClearStencil
#define glColorMask kes_glColorMask
#define glCompileShader kes_glCompileShader
#define glCompressedTexSubImage2D kes_glCompressedTexSubImage2D
#define glCreateProgram kes_glCreateProgram
#define glCreateShader kes_glCreateShader
#define glCullFace kes_glCullFace
#define glDeleteBuffers kes_glDeleteBuffers
#define glDeleteFramebuffers kes_glDeleteFramebuffers
#define glDeleteProgram kes_glDeleteProgram
#define glDeleteShader kes_glDeleteShader
#define glDeleteTextures kes_glDeleteTextures
#define glDepthFunc kes_glDepthFunc
#define glDepthMask kes_glDepthMask
#define glDepthRangef kes_glDepthRangef
#define glDisable kes_glDisable
#define glDrawArrays kes_glDrawArrays
#define glDrawElements kes_glDrawElements
#define glDrawElementsInstanced kes_glDrawElementsInstanced
#define glDrawRangeElements kes_glDrawRangeElements
#define glEnable kes_glEnable
#define glEnableVertexAttribArray kes_glEnableVertexAttribArray
#define glFinish kes_glFinish
#define glFlush kes_glFlush
#define glFramebufferRenderbuffer kes_glFramebufferRenderbuffer
#define glFramebufferTexture2D kes_glFramebufferTexture2D
#define glGenBuffers kes_glGenBuffers
#define glGenFramebuffers kes_glGenFramebuffers
#define glGenRenderbuffers kes_glGenRenderbuffers
#define glGenSamplers kes_glGenSamplers
#define glGenTextures kes_glGenTextures
#define glGenVertexArrays kes_glGenVertexArrays
#define glGetError kes_glGetError
#define glGetIntegerv kes_glGetIntegerv
#define glGetProgramBinary kes_glGetProgramBinary
#define glGetProgramInfoLog kes_glGetProgramInfoLog
#define glGetProgramiv kes_glGetProgramiv
#define glGetActiveUniform kes_glGetActiveUniform
#define glGetUniformLocation kes_glGetUniformLocation
#define glUniform4fv kes_glUniform4fv
#define glGetShaderInfoLog kes_glGetShaderInfoLog
#define glGetShaderiv kes_glGetShaderiv
#define glGetString kes_glGetString
#define glInvalidateFramebuffer kes_glInvalidateFramebuffer
#define glLinkProgram kes_glLinkProgram
#define glMapBufferRange kes_glMapBufferRange
#define glPixelStorei kes_glPixelStorei
#define glPolygonOffset kes_glPolygonOffset
#define glProgramBinary kes_glProgramBinary
#define glProgramParameteri kes_glProgramParameteri
#define glReadPixels kes_glReadPixels
#define glRenderbufferStorage kes_glRenderbufferStorage
#define glSamplerParameteri kes_glSamplerParameteri
#define glScissor kes_glScissor
#define glShaderSource kes_glShaderSource
#define glStencilFuncSeparate kes_glStencilFuncSeparate
#define glStencilMask kes_glStencilMask
#define glStencilMaskSeparate kes_glStencilMaskSeparate
#define glStencilOpSeparate kes_glStencilOpSeparate
#define glTexParameteri kes_glTexParameteri
#define glTexStorage2D kes_glTexStorage2D
#define glTexSubImage2D kes_glTexSubImage2D
#define glUniform1i kes_glUniform1i
#define glUniform2f kes_glUniform2f
#define glUniform4i kes_glUniform4i
#define glUnmapBuffer kes_glUnmapBuffer
#define glUseProgram kes_glUseProgram
#define glVertexAttribBinding kes_glVertexAttribBinding
#define glVertexAttribFormat kes_glVertexAttribFormat
#define glVertexBindingDivisor kes_glVertexBindingDivisor
#define glViewport kes_glViewport
#endif
#endif
