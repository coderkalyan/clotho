// 23.3.3, 10.7: an output net of another width than the net outside is assigned
// to it: missing upper bits are driven to zero and extra ones are dropped.
module narrow(output wire [3:0] o);
  assign o = 4'hB;
endmodule

module wide(output wire [7:0] o);
  assign o = 8'hE7;
endmodule

module top;
  wire [7:0] w;
  wire [3:0] n;
  narrow a(w);
  wide b(n);

  initial begin
    #1 $display("extended %b", w);
    $display("truncated %b", n);
  end
endmodule
