// 7.2.1: members are packed without gaps in a structure of several machine
// words. The structure is the one in the clause's example, 424 bits.
module t;
  typedef struct packed {
    bit [3:0]       GFC;
    bit [7:0]       VPI;
    bit [11:0]      VCI;
    bit             CLP;
    bit [3:0]       PT;
    bit [7:0]       HEC;
    bit [47:0][7:0] Payload;
    bit [2:0]       filler;
  } s_atmcell;
  s_atmcell s;

  initial begin
    s.Payload[7] = 8'hC3;                 // bits 66 to 59
    $display("%b %b", s[66:64], s[63:59]);
    s.GFC = 4'h9;
    $display("%h", s[423:420]);
    s[386:379] = 8'h5A;
    $display("%h", s.Payload[47]);
    s[399:396] = 4'b1010;                 // CLP and the top of PT
    $display("%b %b", s.CLP, s.PT);
  end
endmodule
