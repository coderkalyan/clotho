module test;
  typedef struct packed {
    bit [3:0] GFC;
    bit [7:0] VPI;
    bit [11:0] VCI;
    bit CLP;
    bit [3:0] PT;
    bit [7:0] HEC;
    bit [47:0][7:0] Payload;
    bit [2:0] filler;
  } s_atmcell;
  typedef union packed {
    s_atmcell acell;
    bit [423:0] bit_slice;
    bit [52:0][7:0] byte_slice;
  } u_atmcell;
  u_atmcell u1;

  initial begin
    u1.bit_slice[415:408] = 8'ha7;
    $display("byte 51 %h VPI %h", u1.byte_slice[51], u1.acell.VPI);
    u1.acell.GFC = 4'h9;
    $display("top %h", u1.bit_slice[423:420]);
    u1.byte_slice[0] = 8'h05;
    $display("filler %0d", u1.acell.filler);
  end
endmodule
