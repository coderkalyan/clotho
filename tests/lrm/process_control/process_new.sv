// 9.7: users cannot create a process with new.
module t;
  process p;

  initial begin
    p = new;
    $display("done");
  end
endmodule
