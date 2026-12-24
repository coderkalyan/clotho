// 28.3.6: the LSB goes to the instance at the right-hand index, whichever way the range runs.
module child (input d);
endmodule

module top;
  logic [3:0] a = 4'b0010;
  child dn [3:0] (a);
  child up [1:4] (a);
  initial begin
    #1;
    $display("[3:0] 3=%b 2=%b 1=%b 0=%b", dn[3].d, dn[2].d, dn[1].d, dn[0].d);
    $display("[1:4] 1=%b 2=%b 3=%b 4=%b", up[1].d, up[2].d, up[3].d, up[4].d);
  end
endmodule
