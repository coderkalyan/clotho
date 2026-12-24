// 15.5.1, 10.4.2 (ruling): a process woken by a nonblocking update runs after
// all updates of the same NBA batch. The process woken by ->> therefore sees
// an assignment executed after the ->>.
module t;
   event e;
   bit q = 0;
   initial @e $display("q = %b", q);
   initial begin
      #1 ->> e;
      q <= 1;
   end
endmodule
