// 9.4.2.2: @* waits for "an index variable on the left-hand side", also when the target is a
// member of the selected element or an element of a member.
module top;
  typedef struct { logic [3:0] f; logic [3:0] g; } e_t;
  struct { logic [3:0] a [2]; logic [3:0] b; } s;
  e_t m [2];
  logic [3:0] src = 4'h5;
  int i = 0, j = 0;
  always @* m[i].f = src;
  always @* s.a[j] = src;
  initial begin
    #1 $display("%h %h %h %h", m[0].f, m[1].f, s.a[0], s.a[1]);
    i = 1;
    #1 $display("%h %h %h %h", m[0].f, m[1].f, s.a[0], s.a[1]);
    j = 1;
    #1 $display("%h %h %h %h", m[0].f, m[1].f, s.a[0], s.a[1]);
  end
endmodule
