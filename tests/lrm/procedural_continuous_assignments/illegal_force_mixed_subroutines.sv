// 10.6.2: the procedural assignment and the force are each in a subroutine.
module top;
  logic a = 1'b0;
  logic [1:0] v;
  assign v[0] = a;
  task write_high();
    v[1] = 1'b1;
  endtask
  function void hold();
    force v = 2'b01; // illegal
  endfunction
  initial begin
    write_high();
    hold();
  end
endmodule
