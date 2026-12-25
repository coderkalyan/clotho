// A pragma with an unknown name has no effect, whatever expressions follow it
// (22.11).
`pragma vendor_x
`pragma vendor_x fast
`pragma vendor_x level = 3, name = "text", mode = quick
`pragma vendor_x 8'hff, "text", (a, b = (1, 2)), c = (3)
module t;
`pragma vendor_x fast
  initial begin
`pragma vendor_x fast
    $display("done");
  end
endmodule
