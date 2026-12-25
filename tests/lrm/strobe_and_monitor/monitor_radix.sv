// $monitor, $monitorb, $monitoro and $monitorh differ only in the default radix.
module top;
  logic [7:0] vd, vb, vo, vh;

  initial begin
    $monitor(vd);
    vd = 8'hA5;
    #10 $monitorb(vb);
    vb = 8'hA5;
    #10 $monitoro(vo);
    vo = 8'hA5;
    #10 $monitorh(vh);
    vh = 8'hA5;
    #10 $finish;
  end
endmodule
