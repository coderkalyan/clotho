// 11.4.5: === and !== match x and z bits exactly and never give x.
module t;
  logic [3:0] a, b;
  initial begin
    a = 4'b01xz; b = 4'b01xz;
    $display("01xz 01xz: === %b !== %b", a === b, a !== b);
    a = 4'b01xz; b = 4'b01zx;
    $display("01xz 01zx: === %b !== %b", a === b, a !== b);
    a = 4'b0001; b = 4'b000x;
    $display("0001 000x: === %b !== %b", a === b, a !== b);
  end
endmodule
