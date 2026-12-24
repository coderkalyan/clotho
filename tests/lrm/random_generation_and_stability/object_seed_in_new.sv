// 18.14.3, 18.15: an object can seed itself in new. That seed replaces the one
// from the creating thread, for a randomize() in new and for later ones.
module top;
  class Packet;
    rand int header;
    int      in_new;

    function new(int seed);
      this.srandom(seed);
      void'(this.randomize());
      in_new = header;
    endfunction
  endclass

  Packet p1, p2;

  initial begin
    p1 = new(200);
    p2 = new(200);
    void'(p1.randomize());
    void'(p2.randomize());
    $display("in new: %b", p1.in_new == p2.in_new);
    $display("after new: %b", p1.header == p2.header);
  end
endmodule
