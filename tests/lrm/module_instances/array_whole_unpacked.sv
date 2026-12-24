// 23.3.3.5: an unpacked array of the size and type of the port goes whole to each
// instance, even when it has as many elements as there are instances.
module top;
  logic [7:0] s[3] = '{8'h11, 8'h22, 8'h33};
  show u[3](s);
  initial begin
    #1;
    $display("0: %h %h %h", u[0].s[0], u[0].s[1], u[0].s[2]);
    $display("1: %h %h %h", u[1].s[0], u[1].s[1], u[1].s[2]);
    $display("2: %h %h %h", u[2].s[0], u[2].s[1], u[2].s[2]);
  end
endmodule

module show(input logic [7:0] s[3]);
endmodule
