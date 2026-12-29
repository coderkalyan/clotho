// Ruling on 9.4.2.2: @* leaves out a variable that is only unpacked into, so another write to it is not undone.
module top;
  logic [7:0] a, b;
  logic [15:0] c;
  always @* {>>{a, b}} = c;
  initial begin
    #1 c = 16'h0304;
    #1 a = 8'hFF;
    #1 $display("%h %h", a, b);
  end
endmodule
