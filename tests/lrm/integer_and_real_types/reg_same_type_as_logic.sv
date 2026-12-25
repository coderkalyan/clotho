// 6.11.2: logic and reg denote the same type, so a reg can be passed to a ref logic.
module top;
  reg [3:0] r;
  function automatic void fill(ref logic [3:0] v);
    v = 4'b1x0z;
  endfunction
  initial begin
    fill(r);
    $display("%b", r);
  end
endmodule
