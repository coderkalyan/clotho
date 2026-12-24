// 10.6.1: deassign, or a new assign, ends the assign of the variables it names and of
// no other variable of the same concatenation.
module top;
  logic [7:0] x = 8'h12;
  logic [3:0] y = 4'ha;
  logic [3:0] p;
  logic [3:0] q;

  initial begin
    assign {p, q} = x;
    #1 deassign p;
    #1 x = 8'h34;
    #1 $display("p deassigned, x changed: %h %h", p, q);
    p = 4'h9;
    q = 4'h9;
    #1 $display("both written: %h %h", p, q);
    assign {p, q} = x;
    #1 assign q = y;
    #1 x = 8'h56;
    #1 $display("q reassigned, x changed: %h %h", p, q);
    deassign {p, q};
    p = 4'h1;
    q = 4'h2;
    #1 $display("both deassigned and written: %h %h", p, q);
    x = 8'h78;
    y = 4'hb;
    #1 $display("sources changed: %h %h", p, q);
  end
endmodule
