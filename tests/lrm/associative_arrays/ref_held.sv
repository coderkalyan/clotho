// 13.5.2, 7.10.3: a task holds a reference to an element of a queue inside an entry
// while time passes. New entries and push_back leave it valid; deleting the entry
// outdates it without bringing the entry back.
module top;
  int q[string][$];
  task automatic hold(string name, ref int r);
    #5 r += 100;
    $display("%s: r %0d", name, r);
  endtask
  initial begin
    q["k"] = {7};
    fork
      hold("kept", q["k"][0]);
    join_none
    #1;
    q["a"] = {1};
    q["k"].push_back(8);
    #9;
    $display("value %0d size %0d", q["k"][0], q["k"].size());
    fork
      hold("deleted", q["k"][0]);
    join_none
    #1;
    q.delete("k");
    #9;
    $display("exists %0d", q.exists("k"));
  end
endmodule
