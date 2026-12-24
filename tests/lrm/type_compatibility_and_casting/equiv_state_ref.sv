// A 2-state type is not equivalent to the 4-state type of the same size.
module top;
  bit [7:0] v;
  function automatic void set(ref logic [7:0] x);
    x = 1;
  endfunction
  initial begin
    set(v);
    $display("done");
  end
endmodule
