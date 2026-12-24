// Packed structures and multidimensional packed arrays are integral, so they can
// receive the string too.
module swrite_packed_types;
  struct packed {
    logic [7:0] first;
    logic [7:0] second;
  } p;
  logic [0:2][7:0] m;

  initial begin
    $swrite(p, "%0d", 47);
    $swrite(m, "%0d", 589);
    $display("%h %h", p.first, p.second);
    $display("%h %h %h", m[0], m[1], m[2]);
  end
endmodule
