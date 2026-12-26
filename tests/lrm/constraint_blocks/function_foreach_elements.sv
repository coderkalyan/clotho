// Each element is a random variable of its own. An element that depends on a function of the
// previous one gives an order of the elements, not a circle (18.4, 18.5.7.1, 18.5.11).
module t;
  class C;
    rand bit [7:0] a[4];
    function bit [7:0] twice(bit [7:0] v);
      return 2 * v;
    endfunction
    constraint c {
      a[0] inside {[1:4]};
      foreach (a[i]) if (i > 0) a[i] == twice(a[i - 1]);
    }
  endclass

  C c;
  int failures;
  bit wrong;
  bit [4:0] seen;

  // A value of a[0] is missing after 1000 calls with probability below 1e-120.
  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failures++;
      else begin
        if (c.a[1] != 2 * c.a[0] || c.a[2] != 4 * c.a[0] || c.a[3] != 8 * c.a[0]) wrong = 1;
        seen[c.a[0]] = 1;
      end
    end
    $display("failures: %0d", failures);
    $display("values: %s", wrong ? "wrong" : "ok");
    $display("a[0] seen: %b", seen);
  end
endmodule
