// 28.16.2: a force statement can put a trireg net in the z state.
module top;
  trireg #(0, 0, 50) c;
  assign c = 1'b1;
  initial begin
    #100 $display("%0d c=%b", $time, c);
    force c = 1'bz;
    #1 $display("%0d c=%b", $time, c);
    $finish;
  end
endmodule
