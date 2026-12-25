// 7.4.5: with an x bit in the index, writing part of an element, updating it in place or
// writing one of its members does nothing.
module test;
  typedef struct {
    int a;
    int b;
  } rec_t;
  logic [7:0] d[];
  rec_t s[];
  logic [3:0] ix;
  initial begin
    d = new[2];
    d[0] = 8'h11;
    d[1] = 8'h22;
    s = new[2];
    s[0].a = 3;
    s[1].a = 4;
    ix = 4'b000x;
    d[ix][7:4] = 4'hf;
    $display("part %h %h", d[0], d[1]);
    d[ix][2] = 1'b1;
    $display("bit %h %h", d[0], d[1]);
    d[ix] += 8'd1;
    $display("update %h %h", d[0], d[1]);
    s[ix].a = 5;
    $display("member %0d %0d", s[0].a, s[1].a);
  end
endmodule
