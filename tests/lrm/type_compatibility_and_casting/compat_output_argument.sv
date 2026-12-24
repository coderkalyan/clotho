// An output argument is assigned from formal to actual, so an int formal cannot fill an enum.
module top;
  typedef enum {A = 3, B = 5} e_t;
  e_t e;
  function automatic void give(output int x);
    x = 5;
  endfunction
  initial begin
    give(e);
    $display("done");
  end
endmodule
