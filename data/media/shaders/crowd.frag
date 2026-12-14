#version 150

#pragma optimize(on)

in vec3 frag_color;
in vec3 frag_normal;

out vec4 stdout0;
out vec4 stdout1;
out vec4 stdout2;

void main(void) {
  stdout0 = vec4(frag_color, 0.06);
  stdout1 = vec4(normalize(frag_normal), 0.14);
  stdout2 = vec4(0.0, 0.0, 0.0, 0.04);
}

