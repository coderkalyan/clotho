// 11.4.14.3, A.8.5: selects and members can be unpack targets; only the selected part changes.
module top;
  class H;
    byte m = 8'h00;
    byte untouched = 8'h77;
  endclass
  H h;
  logic [15:0] v = 16'hFFFF;
  byte arr [3] = '{8'h01, 8'h02, 8'h03};
  byte q [$] = '{8'h04, 8'h05};
  wire [15:0] net;
  assign net = v;
  initial begin
    h = new;
    #1;
    {>>{v[11:4], arr[1], q[0], h.m}} = 32'hA1B2C3D4;
    $display("part-select %h", v);
    $display("array element %h %h %h", arr[0], arr[1], arr[2]);
    $display("queue element %h %h", q[0], q[1]);
    $display("property %h %h", h.m, h.untouched);
    #1 $display("net %h", net);
  end
endmodule
