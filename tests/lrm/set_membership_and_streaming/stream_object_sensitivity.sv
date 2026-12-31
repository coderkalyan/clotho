// Ruling on 9.4.2.2 and 9.2.2.2.1: with a streamed object, @* waits for a new handle but not for a change of a
// member, and always_comb waits for neither.
module top;
  class C;
    byte a = 1;
    byte b = 2;
  endclass
  C c = new;
  C d = new;
  logic [15:0] x, y;
  always @* x = {>>{c}};
  always_comb y = {>>{c}};
  initial begin
    #1 c.a = 5;
    #1 $display("member changed: @* %h always_comb %h", x, y);
    d.a = 7;
    c = d;
    #1 $display("handle changed: @* %h always_comb %h", x, y);
  end
endmodule
