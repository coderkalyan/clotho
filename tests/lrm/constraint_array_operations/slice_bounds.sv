// A slice of a queue is cut to the queue by the values of its bounds, whatever their width
// (7.10.1), and a bound of a slice of an array is not cut to a narrower index.
module t;
  class C;
    bit [3:0] q[$] = '{1, 2, 3, 4};
    longint unsigned b = '1;
    rand bit [3:0] x;
    constraint c { x inside {q[1:b]}; }
  endclass

  class D;
    bit [3:0] a[4] = '{1, 2, 3, 4};
    bit [63:0] b = 64'h1_0000_0000;
    rand bit [3:0] x;
    constraint c { x inside {a[b +: 2]}; }
  endclass

  C c = new;
  D d = new;
  bit seen[16];
  bit failed;

  initial begin
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $write("failed: %0d, x:", failed);
    foreach (seen[k]) if (seen[k]) $write(" %0d", k);
    $write("\n");
    $display("beyond the array: %0d", d.randomize());
  end
endmodule
