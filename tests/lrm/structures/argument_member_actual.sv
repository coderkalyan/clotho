// 13.5, 7.2.1: a member can be the actual of an output or inout argument, also
// a member of a packed structure; its neighbours keep their values.
module t;
  struct {
    int a;
    int b;
    int c;
  } s;
  struct packed {
    logic [3:0] h;
    logic [3:0] m;
    logic [3:0] l;
  } p;

  task automatic bump(inout int v);
    v = v + 10;
  endtask

  task automatic set4(output logic [3:0] v);
    v = 4'hF;
  endtask

  initial begin
    s.a = 1;
    s.b = 2;
    s.c = 3;
    p = 12'h123;
    bump(s.b);
    set4(p.m);
    $display("%0d %0d %0d", s.a, s.b, s.c);
    $display("%h", p);
  end
endmodule
