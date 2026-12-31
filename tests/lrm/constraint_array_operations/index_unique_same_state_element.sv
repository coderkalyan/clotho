// Two random indexes into a state array: one element selected twice is one member of the unique
// group, and two elements that hold the same value are two members (ruling on 18.5.4). s[0] and
// s[1] are both 5, so 0 with 1 is excluded, and 0 with 0 is not.
module t;
  class C;
    rand bit [1:0] y, z;
    bit [3:0] s[4] = '{5, 5, 7, 9};
    constraint u { unique {s[y], s[z]}; }
  endclass

  C c;
  bit failed;
  bit seen[16];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[{c.y, c.z}] = 1;
    end
    $display("failed: %0d", failed);
    $write("yz:");
    foreach (seen[k]) if (seen[k]) $write(" %0d%0d", k / 4, k % 4);
    $write("\n");
  end
endmodule
