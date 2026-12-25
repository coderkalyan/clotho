// 11.4.13: array elements are compared by the rule for their type, in every kind of unpacked array.
module top;
  class C;
    int v;
  endclass
  string s;
  string string_queue [$] = '{"ab", "cd"};
  string string_assoc [int];
  string string_nested [2][2] = '{'{"a", "b"}, '{"c", "d"}};
  real r;
  real real_queue [$] = '{1.25, 2.5};
  C stored, other;
  C handle_queue [$];
  int i;
  int int_dynamic [];
  bit hit, miss;
  task show(string name);
    $display("%s %b %b", name, hit, miss);
  endtask
  initial begin
    s = "cd"; hit = s inside {string_queue};
    s = "ef"; miss = s inside {string_queue};
    show("string queue");
    string_assoc[1] = "m";
    string_assoc[2] = "n";
    s = "n"; hit = s inside {string_assoc};
    s = "o"; miss = s inside {string_assoc};
    show("string associative array");
    s = "c"; hit = s inside {string_nested};
    s = "e"; miss = s inside {string_nested};
    show("nested string array");
    r = 2.5; hit = r inside {real_queue};
    r = 1.0; miss = r inside {real_queue};
    show("real queue");
    stored = new;
    other = new;
    handle_queue.push_back(stored);
    hit = stored inside {handle_queue};
    miss = other inside {handle_queue};
    show("handle queue");
    int_dynamic = new[2];
    int_dynamic[0] = 8;
    int_dynamic[1] = 9;
    i = 9; hit = i inside {int_dynamic};
    i = 1; miss = i inside {int_dynamic};
    show("dynamic array");
  end
endmodule
