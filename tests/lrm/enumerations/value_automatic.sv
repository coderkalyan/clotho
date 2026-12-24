// 6.19: the first name gets 0; a name without a value gets the previous name's value plus 1.
module top;
  enum {a, b = 7, c} from_zero;
  enum {p = 5, q = 2, r} falling;
  enum {m = -2, n, o, s} negative;
  initial begin
    $display("from zero %0d %0d %0d", a, b, c);
    $display("falling %0d %0d %0d", p, q, r);
    $display("negative %0d %0d %0d %0d", m, n, o, s);
  end
endmodule
