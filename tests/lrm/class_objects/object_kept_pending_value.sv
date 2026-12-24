// 8.29, 10.4.2: an object is kept while its only handle is the value of a
// pending nonblocking assignment. The garbage invites the simulator to reclaim
// memory meanwhile; no amount guarantees that it does.
class Junk;
  int data[1024];
endclass

class C;
  int id;
  function new(int id);
    this.id = id;
  endfunction
endclass

module top;
  C h, p;
  Junk junk;
  initial begin
    p = new(3);
    h <= #20 p;
    p = null;
    repeat (10) begin
      #1;
      repeat (1000) junk = new;
    end
    $display("before: null %0d", h == null);
    #15;
    $display("after: id %0d", h.id);
  end
endmodule
