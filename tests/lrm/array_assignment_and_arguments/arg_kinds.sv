module top;
  string f [5:4];
  string d [];
  string q [$];
  task automatic to_fixed(string arr [2:1]);
    $display("fixed: %s %s", arr[2], arr[1]);
  endtask
  task automatic to_dynamic(string arr []);
    $display("dynamic %0d: %s %s", arr.size(), arr[0], arr[1]);
  endtask
  task automatic to_queue(string arr [$]);
    $display("queue %0d: %s %s", arr.size(), arr[0], arr[1]);
  endtask
  initial begin
    f = '{"f0", "f1"};
    d = '{"d0", "d1"};
    q = '{"q0", "q1"};
    to_fixed(f);
    to_dynamic(f);
    to_dynamic(d);
    to_dynamic(q);
    to_queue(f);
    to_queue(d);
    to_queue(q);
    $finish;
  end
endmodule
