module top;
  task show(a, int b);
    $display("bits %0d value %b, bits %0d", $bits(a), a, $bits(b));
  endtask
  initial show(1'bx, 3);
endmodule
