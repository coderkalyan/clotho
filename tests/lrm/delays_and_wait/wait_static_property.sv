// 8.9, 9.4.3: a static property is one variable that exists without any object, so a
// static task can wait on it, wherever in the class its writer is declared.
`timescale 1ns/1ns
module top;
  class Queued;
    static int q [$];
    static task watch();
      wait (q.size() == 1) $display("queue %0d", $time);
    endtask
  endclass
  class WaitFirst;
    static int n;
    static task watch();
      wait (n == 1) $display("wait declared first %0d", $time);
    endtask
    static function void set();
      n = 1;
    endfunction
  endclass
  class WriteFirst;
    static int n;
    static function void set();
      n = 1;
    endfunction
    static task watch();
      wait (n == 1) $display("write declared first %0d", $time);
    endtask
  endclass
  initial Queued::watch();
  initial WaitFirst::watch();
  initial WriteFirst::watch();
  initial begin
    #10 Queued::q.push_back(1);
    #10 WaitFirst::set();
    #10 WriteFirst::set();
  end
endmodule
