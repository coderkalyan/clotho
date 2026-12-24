module top;
  string d [];
  string q [$];
  task automatic to_fixed(string arr [2:1]);
    $display("inside: %s %s", arr[2], arr[1]);
    arr[2] = "z";
  endtask
  initial begin
    d = '{"d0", "d1"};
    q = '{"q0", "q1"};
    to_fixed(d);
    to_fixed(q);
    $display("outside: %s %s", d[0], q[0]);
    $finish;
  end
endmodule
