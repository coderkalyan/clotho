// 9.4.2, 9.4.3: a change to a property counts whatever makes it. Each line prints the
// time of its write. A write through a ref argument is seen at once (13.5.2), not
// when the task returns, one time unit later.
`timescale 1ns/1ns
module top;
  typedef struct { int x; } inner_t;
  typedef struct { int id; inner_t part; } outer_t;
  typedef struct { int high, low; } pair_t;
  typedef struct { string name; int items [$]; } record_t;

  class Node;
  endclass

  class Base;
    int q [$];
    Node h;
    function void push(int item);
      q.push_back(item);
    endfunction
    function void link();
      h = new;
    endfunction
  endclass

  class Derived extends Base;
    task watch();
      fork
        wait (q.size() == 1) $display("inherited queue %0d", $time);
        wait (h != null) $display("inherited handle %0d", $time);
      join
    endtask
  endclass

  class Data;
    int list [$] = {0, 0};
    outer_t whole;
    outer_t half;
    record_t named;
    record_t filled;
    int copied [2];
    int sorted [3] = '{3, 1, 2};
    int sorted_queue [$] = {3, 1, 2};
    int reversed [3] = '{1, 2, 3};
    pair_t unpacked;
    pair_t scanned;
    int dynamic_array [] = new[3];
    int by_element [2];
    inner_t by_struct;
    string by_string;
    task watch_copies();
      fork
        wait (named.name == "go") $display("struct with string %0d", $time);
        wait (filled.items.size() == 1) $display("struct with queue %0d", $time);
      join
    endtask
  endclass

  task automatic write_int(ref int target);
    target = 5;
    #1;
  endtask
  task automatic write_struct(ref inner_t target);
    target.x = 5;
    #1;
  endtask
  task automatic write_string(ref string target);
    target = "go";
    #1;
  endtask

  Derived c = new;
  Data o = new, other = new;
  outer_t outer_source = '{1, '{5}};
  inner_t inner_source = '{5};
  int array_source [2] = '{4, 5};

  initial c.watch();
  initial o.watch_copies();
  initial
    fork
      wait (o.list[1] == 5) $display("queue element %0d", $time);
      wait (o.whole.part.x == 5) $display("whole struct %0d", $time);
      wait (o.half.part.x == 5) $display("inner struct %0d", $time);
      wait (o.copied[1] == 5) $display("whole array %0d", $time);
      wait (o.sorted[0] == 1) $display("sort %0d", $time);
      wait (o.sorted_queue[0] == 1) $display("queue sort %0d", $time);
      wait (o.reversed[0] == 3) $display("reverse %0d", $time);
      wait (o.unpacked.low == 2) $display("streaming unpack %0d", $time);
      wait (o.scanned.low == 42) $display("sscanf %0d", $time);
      wait (o.dynamic_array[1] == 5) $display("dynamic element %0d", $time);
      wait (o.dynamic_array.size() == 0) $display("dynamic delete %0d", $time);
      wait (o.by_element[1] == 5) $display("ref element %0d", $time);
      wait (o.by_struct.x == 5) $display("ref struct %0d", $time);
      wait (o.by_string == "go") $display("ref string %0d", $time);
    join

  initial begin
    other.named.name = "go";
    other.filled.items.push_back(1);
    #1 c.push(1);
    #1 c.link();
    #1 o.list[1] = 5;
    #1 o.whole = outer_source;
    #1 o.half.part = inner_source;
    #1 o.named = other.named;
    #1 o.filled = other.filled;
    #1 o.copied = array_source;
    #1 o.sorted.sort();
    #1 o.sorted_queue.sort();
    #1 o.reversed.reverse();
    #1 {>>{o.unpacked}} = 64'h0000_0001_0000_0002;
    #1 void'($sscanf("42", "%d", o.scanned.low));
    #1 o.dynamic_array[1] = 5;
    #1 o.dynamic_array.delete();
    #1 write_int(o.by_element[1]);
    #1 write_struct(o.by_struct);
    #1 write_string(o.by_string);
  end
endmodule
