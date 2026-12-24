// Packed types of different sizes are not equivalent.
module top;
  logic [8:0] v;
  function automatic void set(ref logic [7:0] x);
    x = 1;
  endfunction
  initial begin
    set(v);
    $display("done");
  end
endmodule
