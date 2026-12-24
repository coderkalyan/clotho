// 11.5.1, 10.2 (Table 10-1): an indexed part-select with a constant base is a
// legal continuous target. It drives only its own bits, and in a packed array
// of nets its base and width count elements.
module t;
  wire [7:0]      up, down;
  wire [3:0][3:0] elements;
  assign up[2 +: 4] = 4'hf;
  assign down[5 -: 4] = 4'ha;
  assign elements[1 +: 2] = 8'h32;
  initial begin
    #1 $display("up %b", up);
    $display("down %b", down);
    $display("elements %b", elements);
  end
endmodule
