// 8.6: outside its class a method is not called as a plain function.
class Packet;
  integer status = 1;
  function integer current_status();
    return status;
  endfunction
endclass

module top;
  Packet p = new;
  integer status;
  initial begin
    status = current_status(p);
  end
endmodule
