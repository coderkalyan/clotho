// The cycle belongs to the object that has the variable. It goes on whether the object is
// randomized through its container or directly (18.4.2, 18.5.8).
module t;
  class Inner;
    randc bit [1:0] x;
  endclass

  class Outer;
    rand Inner inner;
  endclass

  Outer o;
  int failures;
  bit incomplete;
  bit [3:0] seen;

  initial begin
    o = new;
    o.inner = new;
    repeat (50) begin
      seen = 0;
      repeat (2) begin
        if (o.randomize() != 1) failures++;
        seen[o.inner.x] = 1;
        if (o.inner.randomize() != 1) failures++;
        seen[o.inner.x] = 1;
      end
      if (seen != 4'b1111) incomplete = 1;
    end
    $display("failures: %0d", failures);
    $display("cycles: %s", incomplete ? "wrong" : "ok");
  end
endmodule
