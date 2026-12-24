module top;
  logic y;
  task show(input int a, output b);
    $display("bits %0d, bits %0d value %b", $bits(a), $bits(b), b);
  endtask
  initial show(3, y);
endmodule
