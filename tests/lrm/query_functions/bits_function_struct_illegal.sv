// 20.6.2: $bits may not enclose a function that returns a dynamically sized type, such as a structure with a queue.
module top;
  typedef struct {
    byte a;
    byte q [$];
  } packet_t;
  function automatic packet_t f();
    packet_t p;
    return p;
  endfunction
  initial begin
    $display("%0d", $bits(f()));
  end
endmodule
