// n equals the size, but it is a random variable also after the size is chosen. A
// condition on n is therefore not a guard: the last iteration refers to an element
// past the end, and every call fails.
module top;
  class C;
    rand bit [3:0] a[], n;
    constraint sizes { a.size() == n; n inside {[1:3]}; }
    constraint sorted { foreach (a[i]) (i < n - 1) -> a[i + 1] >= a[i]; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.a = '{4, 7};
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.a.size() != 2 || c.a[0] != 4 || c.a[1] != 7) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
