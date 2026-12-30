// Ruling on 10.6.2: a force can have a stream of whole variables as its target; it follows its source until the release.
module top;
  logic [7:0] a, b;
  logic [15:0] c = 16'h0102;
  initial begin
    force {>>{a, b}} = c;
    #1 c = 16'h0304;
    a = 8'hFF;
    #1 $display("forced %h %h", a, b);
    release {>>{a, b}};
    a = 8'hFF;
    $display("released %h %h", a, b);
  end
endmodule
