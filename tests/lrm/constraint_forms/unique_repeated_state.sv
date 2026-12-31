// A state variable that is listed twice is one member too. 18.5.4 does not mention repetition,
// so this is a ruling on its "group of variables".
module t;
  class C;
    rand bit [1:0] x;
    bit [1:0] s;
    constraint variable { unique {x, s, s}; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    c.s = 2;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
