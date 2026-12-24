// 15.3.3: waiting processes are served in the order in which they arrived,
// which here is not the order in which they appear.
module top;
  semaphore s = new;
  int third, first, second;

  initial begin
    #3 s.get();
    third = $time;
  end

  initial begin
    #1 s.get();
    first = $time;
  end

  initial begin
    #2 s.get();
    second = $time;
  end

  initial begin
    #10 s.put();
    #10 s.put();
    #10 s.put();
    #10 $display("first to arrive: %0d", first);
    $display("second to arrive: %0d", second);
    $display("third to arrive: %0d", third);
  end
endmodule
