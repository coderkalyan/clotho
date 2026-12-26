// A constrained enum variable takes only named values that satisfy the constraint (18.3).
module t;
  typedef enum bit [2:0] {A = 1, B = 3, C6 = 6} e_t;

  class C;
    rand e_t e;
    constraint c { e > A; }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.e] = 1;
    end
    $display("failed: %0d", failed);
    $write("e:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
