module top;
  byte p = -1;
  task show(input byte a, b);
    $display("bits %0d value %0d", $bits(b), b);
  endtask
  initial show(p, p);
endmodule
