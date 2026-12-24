// 11.4.14.3: the source may be an unpacked array; its left-most element comes first.
module top;
  logic [10:0] up [3:0];
  logic [11:1] p1, p2, p3, p4;
  initial begin
    up[3] = 11'h123;
    up[2] = 11'h456;
    up[1] = 11'h789;
    up[0] = 11'h0AB;
    {>>{p1, p2, p3, p4}} = up;
    $display("%h %h %h %h", p1, p2, p3, p4);
  end
endmodule
