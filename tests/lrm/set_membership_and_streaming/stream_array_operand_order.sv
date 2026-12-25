// 11.4.14.1: array elements are streamed in foreach order, from the left bound to the right one.
module top;
  byte down [2:0];
  byte up [0:2];
  logic [3:0] nested [0:1][1:0];
  byte q [$] = '{8'h71, 8'h72};
  logic [47:0] r;
  logic [15:0] s;
  initial begin
    down[2] = 8'h11;
    down[1] = 8'h22;
    down[0] = 8'h33;
    up[0] = 8'h44;
    up[1] = 8'h55;
    up[2] = 8'h66;
    r = {>>{down, up}};
    $display("fixed %h", r);
    r = {<<16{down, up}};
    $display("re-ordered across arrays %h", r);
    nested[0][1] = 4'h1;
    nested[0][0] = 4'h2;
    nested[1][1] = 4'h3;
    nested[1][0] = 4'h4;
    s = {>>{nested}};
    $display("nested %h", s);
    s = {>>{q}};
    $display("queue %h", s);
  end
endmodule
