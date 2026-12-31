// A slice in the set of inside reads only its own elements, so an x elsewhere in the array is
// no error (11.4.13, 18.3, ruling).
module t;
  class C;
    rand bit [3:0] x;
    logic [3:0] s[3] = '{4'd4, 4'd6, 4'bxxxx};
    constraint c { x inside {s[0:1]}; }
  endclass

  C c;
  bit failed;
  bit seen[16];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[k]) if (seen[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
