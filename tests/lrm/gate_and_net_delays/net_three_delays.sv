// 28.16: three delays on a net are legal; the legal twin of net_four_delays.
module top;
  wire #(1, 2, 3) w;
  initial begin
    #100 $display("done");
    $finish;
  end
endmodule
