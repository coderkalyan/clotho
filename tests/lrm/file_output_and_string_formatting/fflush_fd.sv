// $fflush of a file descriptor writes the buffered output and leaves the file open.
module fflush_fd;
  integer f;

  task show(string name);
    integer r, ch;
    r = $fopen(name, "r");
    $write("[");
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    f = $fopen("file_output_and_string_formatting_fflush_fd.txt", "w");
    $fwrite(f, "one");
    $fflush(f);
    show("file_output_and_string_formatting_fflush_fd.txt");
    $fwrite(f, ",two");
    $fclose(f);
    show("file_output_and_string_formatting_fflush_fd.txt");
  end
endmodule
