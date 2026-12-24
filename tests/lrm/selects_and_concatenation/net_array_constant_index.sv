// 11.8.1, 10.2 (Table 10-1): a constant index has the sign of its own type, so
// 2'd2 names element 2 of a net array and not element -2.
module t;
  localparam logic [1:0] P = 2'd1;
  wire [3:0] n [0:2];
  assign n[P] = 4'd5;
  assign n[2'd2] = 4'd6;
  initial #1 $display("%b %b %b", n[0], n[1], n[2]);
endmodule
