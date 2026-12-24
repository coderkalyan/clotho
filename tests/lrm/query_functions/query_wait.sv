// 9.4.2: a change of the size of an array that a system function refers to
// makes the event expression be evaluated again.
module top;
  byte stream[$];
  int  words[$];
  initial begin
    wait ($bits(stream) > 60);
    $display("bits at %0d", $time);
  end
  initial begin
    wait ($size(words) == 3);
    $display("size at %0d", $time);
  end
  initial begin
    for (int i = 0; i < 10; i++) begin
      #1 stream.push_back(8'd1);
    end
    for (int i = 0; i < 5; i++) begin
      #1 words.push_back(1);
    end
    $display("done");
  end
endmodule
