// An ordering can name a variable of a contained object and one of the container (18.5.8, 18.5.9).
module t;
  class Inner;
    rand bit s;
  endclass

  class Outer;
    rand Inner inner;
    rand bit [3:0] d;
    constraint c {
      inner.s -> d == 0;
      solve inner.s before d;
    }
  endclass

  Outer o;
  int ones;
  bit wrong;

  // s is 1 in 2000 calls. By the Hoeffding bound the probability of a count outside 1800 to 2200
  // is below 5e-9. Without the ordering s would be 1 in 1 of 17 calls.
  initial begin
    o = new;
    o.inner = new;
    repeat (4000) begin
      if (o.randomize() != 1 || (o.inner.s && o.d != 0)) wrong = 1;
      ones += o.inner.s;
    end
    $display("values: %s", wrong ? "wrong" : "ok");
    $display("s is uniform: %s", ones >= 1800 && ones <= 2200 ? "ok" : "wrong");
  end
endmodule
