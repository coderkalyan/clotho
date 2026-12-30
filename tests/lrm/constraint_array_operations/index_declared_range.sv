// A random index is a declared index of the array, which can be negative, descend, or start
// above 0 (7.4.2, 11.5.2). Values below the range are outside it too (ruling).
module t;
  class C;
    rand bit signed [2:0] i;
    rand bit [2:0] k;
    bit [3:0] rising[-2:1] = '{4, 1, 2, 3};
    bit [3:0] falling[6:4] = '{1, 2, 3};
    constraint c { rising[i] != 4; falling[k] != 1; }
  endclass

  C c;
  bit failed;
  bit seen_i[-4:3];
  bit seen_k[8];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen_i[c.i] = 1;
      seen_k[c.k] = 1;
    end
    $display("failed: %0d", failed);
    $write("rising:");
    foreach (seen_i[j]) if (seen_i[j]) $write(" %0d", j);
    $write("\nfalling:");
    foreach (seen_k[j]) if (seen_k[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
