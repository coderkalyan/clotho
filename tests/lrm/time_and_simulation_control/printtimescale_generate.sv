// The name $printtimescale prints includes the generate block and its index, without
// an argument and with one (20.4.2, 27.4).
`timescale 1us / 1ns
module sub;
  function void show();
    $printtimescale;
  endfunction
endmodule

`timescale 1ns / 1ps
module top;
  for (genvar i = 0; i < 2; i++) begin : g
    sub u();
  end

  initial begin
    g[0].u.show();
    g[1].u.show();
    $printtimescale(g[1].u);
  end
endmodule
