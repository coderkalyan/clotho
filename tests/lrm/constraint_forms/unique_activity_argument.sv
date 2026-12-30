// An argument of randomize() makes a member random that is not declared rand. The members that
// are declared rand keep their values (18.5.4, 18.11).
module t;
  class C;
    rand bit [1:0] a, b;
    bit [1:0] k;
    constraint u { unique {a, b, k}; }
  endclass

  C c;
  bit failed;
  bit seen[4];

  initial begin
    c = new;
    c.a = 0;
    c.b = 1;
    repeat (200) begin
      if (c.randomize(k) != 1 || c.a != 0 || c.b != 1) failed = 1;
      seen[c.k] = 1;
    end
    $display("randomize(k) failed: %0d", failed);
    $write("k:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
