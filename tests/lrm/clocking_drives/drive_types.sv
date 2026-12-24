// 14.16: a drive takes any expression assignment compatible with the type of the
// signal. The second drives are pending from 15 to 25; the signals keep the first
// values until then. A real assigned to an int is rounded (6.12.1).
module t;
  typedef enum { RED, GREEN, BLUE } color_t;
  typedef struct { int n; string s; } rec_t;
  bit clk;
  real r;
  string s;
  color_t e;
  rec_t p, p1 = '{1, "one"}, p2 = '{2, "two"};
  int m[2], m1[2] = '{10, 11}, m2[2] = '{20, 21};
  logic [129:0] w;
  logic [129:0] w1 = {4'b1x01, 30'h0, 32'hcafef00d, 60'h0, 4'b011z};
  logic [129:0] w2 = {4'b0z10, 30'h0, 32'h12345678, 60'h0, 4'bx100};
  int i;
  clocking cb @(posedge clk);
    output r, s, e, p, m, w, i;
  endclocking
  initial repeat (6) #5 clk = !clk;

  task show();
    $display("%0d real: %0.2f", $time, r);
    $display("%0d string: %s", $time, s);
    $display("%0d enum: %s", $time, e.name());
    $display("%0d struct: %0d %s", $time, p.n, p.s);
    $display("%0d array: %0d %0d", $time, m[0], m[1]);
    $display("%0d wide: %b %h %b", $time, w[129:126], w[95:64], w[3:0]);
    $display("%0d rounded: %0d", $time, i);
  endtask

  initial begin
    @(cb);
    cb.r <= 1.25;
    cb.s <= "first";
    cb.e <= GREEN;
    cb.p <= p1;
    cb.m <= m1;
    cb.w <= w1;
    cb.i <= 2.5;
    #1 show();
    @(cb);
    cb.r <= ##1 (-7.5);
    cb.s <= ##1 "second";
    cb.e <= ##1 BLUE;
    cb.p <= ##1 p2;
    cb.m <= ##1 m2;
    cb.w <= ##1 w2;
    cb.i <= ##1 (-2.5);
    #1 show();
    @(cb);
    #1 show();
  end
endmodule
