module top;
  event e [2];
  initial begin
    @(e[0]);
    $display("e0 at %0d", $time);
  end
  initial begin
    @(e[1]);
    $display("e1 at %0d", $time);
  end
  initial begin
    #5;
    -> e[1];
    #5;
    -> e[0];
  end
endmodule
