// A variable can be a member of two unique groups. Both hold, and members of different
// groups can be equal (18.5.4).
module t;
  class C;
    rand bit a, b, c;
    constraint u { unique {a, b}; unique {b, c}; }
  endclass

  C o;
  bit seen[8];
  bit failed;

  initial begin
    o = new;
    repeat (200) begin
      if (o.randomize() != 1) failed = 1;
      seen[{o.a, o.b, o.c}] = 1;
    end
    $display("failed: %0d", failed);
    $write("abc:");
    foreach (seen[i]) if (seen[i]) $write(" %03b", i[2:0]);
    $write("\n");
  end
endmodule
