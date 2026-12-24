// 28.16: up to three delay values can be specified for a net.
module top;
  wire #(1, 2, 3, 4) w;
  initial begin
    #100 $display("done");
    $finish;
  end
endmodule
