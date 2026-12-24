// 9.4.2: a write to the handle p makes the condition be evaluated again, on the
// object p now refers to, and from then on the members of that object count.
`timescale 1ns/1ns
module top;
  class Packet;
    int status = 0;
  endclass
  Packet first, second, p;
  initial begin
    first = new;
    second = new;
    second.status = 1;
    p = first;
    fork
      begin
        wait (p.status == 1) $display("handle %0d", $time);
        wait (p.status == 2) $display("member %0d", $time);
      end
    join_none
    #2 p = second;
    #1 first.status = 2;
    #1 second.status = 2;
  end
endmodule
