// The output variable can be a class property, a queue element or an element of an
// associative array. Assigning an associative element that does not exist creates it.
module output_dynamic_element;
  class holder;
    string text;
    int count;
  endclass

  holder h;
  string q [$];
  string aa [string];

  initial begin
    h = new;
    h.count = 5;
    $swrite(h.text, "p%0d", 1);
    $display("property: %s %0d", h.text, h.count);
    q.push_back("a");
    q.push_back("b");
    q.push_back("c");
    $swrite(q[1], "q%0d", 2);
    $display("queue: %s %s %s", q[0], q[1], q[2]);
    $sformat(aa["key"], "e%0d", 3);
    $display("associative: %0d %s", aa.num(), aa["key"]);
  end
endmodule
