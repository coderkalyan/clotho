// 22.9: `unconnected_drive pulls the unconnected inputs, nets and variables, of
// the modules defined under it, wherever they are instantiated. A port that takes
// its default is connected and is not pulled. The instances here stand under
// pull0, which affects only the module defined there.
`unconnected_drive pull1
module up(input [1:0] n, input var logic v, input d = 1'b0);
endmodule
`nounconnected_drive

module plain(input [1:0] n, input var logic v);
endmodule

`unconnected_drive pull0
module down(input [1:0] n, input var logic v);
endmodule

module top;
  up u(.n(), .v());
  down d(.n(), .v());
  plain p(.n(), .v());

  initial begin
    #1 $display("pull1: net %b variable %b", u.n, u.v);
    $display("pull1: port with a default %b", u.d);
    $display("pull0: net %b variable %b", d.n, d.v);
    $display("defined outside: net %b variable %b", p.n, p.v);
  end
endmodule
`nounconnected_drive
