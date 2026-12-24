// `unconnected_drive pulls every bit of an unconnected port of any size and of a
// packed structure or unpacked array type (22.9).
typedef struct packed { logic [2:0] x; logic y; } pair_t;
`unconnected_drive pull1
module leaf(input [99:0] v, input pair_t s, input logic [1:0] a [2]);
endmodule
`nounconnected_drive
module t;
  leaf u(.v(), .s(), .a());
  initial begin
    #1;
    $display("vector %b", &u.v);
    $display("structure %b", u.s);
    $display("array %b %b", u.a[0], u.a[1]);
  end
endmodule
