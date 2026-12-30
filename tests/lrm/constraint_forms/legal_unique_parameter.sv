// A variable declared outside the class can be a member of a unique group, as a state variable
// (18.5.4).
module t;
  bit [1:0] k = 2;

  class C;
    rand bit [1:0] a;
    constraint u { unique {a, k}; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.a] = 1;
    end
    $display("failed: %0d", failed);
    $write("a:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
