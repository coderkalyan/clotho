// 18.11: the arguments of randomize() are names of properties, so an element of
// an array is illegal there.
module top;
  class C;
    rand int d[];
  endclass

  C p = new;
  int ok;

  initial begin
    p.d = new[4];
    ok = p.randomize(d[0]);
    $display("ok=%0d", ok);
  end
endmodule
